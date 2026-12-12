#include "transport/mailbox.h"
#include "transport/link_lifecycle.h"
#include <unity.h>

using namespace transport;

void setUp() {}
void tearDown() {}

void test_framing_and_bounded_bursts() {
  Mailbox box;
  uint8_t payload[244];
  const uint8_t small[] = {0, 0, 20};
  const uint8_t large[] = {0, 0, 244};
  const uint8_t shortLimit[] = {0, 0, 19};
  const uint8_t oversized[] = {0, 0, 245};
  uint8_t data[245] = {0, 1, 42};

  TEST_ASSERT_TRUE(!box.submit(data, 3));
  TEST_ASSERT_TRUE(!box.submit(shortLimit, 3));
  TEST_ASSERT_TRUE(!box.submit(oversized, 3));
  TEST_ASSERT_TRUE(!box.submit(small, 2));
  TEST_ASSERT_TRUE(box.submit(small, 3));
  TEST_ASSERT_TRUE(!box.submit(large, 3));
  TEST_ASSERT_TRUE(!box.pending.take(payload, sizeof(payload)));
  TEST_ASSERT_TRUE(!box.submit(data, 2));
  TEST_ASSERT_TRUE(!box.submit(data, 21));
  TEST_ASSERT_TRUE(box.submit(data, 20));
  TEST_ASSERT_TRUE(!box.submit(data, 20));
  data[1] = 3;
  TEST_ASSERT_TRUE(!box.submit(data, 20));
  data[1] = 2;
  TEST_ASSERT_TRUE(box.submit(data, 3));
  TEST_ASSERT_TRUE(box.pending.take(payload, sizeof(payload)) == 19 && payload[0] == 42 && payload[18] == 42);
  TEST_ASSERT_TRUE(!box.pending.take(payload, sizeof(payload)));

  box.reset();
  TEST_ASSERT_TRUE(box.submit(large, 3));
  data[1] = 1;
  TEST_ASSERT_TRUE(!box.submit(data, sizeof(data)));
  TEST_ASSERT_TRUE(box.submit(data, 244));
  TEST_ASSERT_TRUE(box.pending.take(payload, sizeof(payload)) == 242);

  box.reset();
  TEST_ASSERT_TRUE(box.submit(small, 3));
  for (unsigned i = 1; i <= 227; ++i) {
    data[1] = data[2] = i;
    TEST_ASSERT_TRUE(box.submit(data, 20));
  }
  TEST_ASSERT_TRUE(box.peak == 4086);
  data[1] = 228;
  TEST_ASSERT_TRUE(!box.submit(data, 20));
  for (unsigned i = 1; i <= 227; ++i) {
    TEST_ASSERT_TRUE(box.pending.take(payload, 18) == 18);
    TEST_ASSERT_TRUE(payload[0] == i);
  }
  TEST_ASSERT_TRUE(box.submit(data, 20));
  box.reset();
  TEST_ASSERT_TRUE(!box.pending.used && !box.peak && !box.limit && box.expected == 1);
}

void test_full_mailbox_preserves_bytes_and_sequence_on_overflow() {
  Mailbox box;
  const uint8_t hello[] = {0, 0, 244};
  uint8_t frame[244] = {};
  TEST_ASSERT_TRUE(box.submit(hello, 3));
  for (uint8_t i = 1; i <= 16; ++i) {
    frame[1] = i;
    TEST_ASSERT_TRUE(box.submit(frame, sizeof(frame)));
  }
  frame[1] = 17;
  TEST_ASSERT_TRUE(box.submit(frame, 226));
  TEST_ASSERT_EQUAL(4096, box.pending.used);
  frame[1] = 18;
  TEST_ASSERT_FALSE(box.submit(frame, 3));
  TEST_ASSERT_EQUAL(4096, box.peak);
  TEST_ASSERT_EQUAL(1, box.pending.take(frame + 2, 1));
  TEST_ASSERT_TRUE(box.submit(frame, 3));
}

void test_sequence_cannot_wrap() {
  Mailbox box;
  const uint8_t hello[] = {0, 0, 20};
  const uint8_t end[] = {255, 255, 1};
  TEST_ASSERT_TRUE(box.submit(hello, 3));
  box.expected = 65535;
  TEST_ASSERT_TRUE(box.submit(end, 3));
  TEST_ASSERT_FALSE(box.submit(hello, 3));
}

void test_only_the_live_peer_can_write_or_complete_an_indication() {
  PeerLink peer;
  TEST_ASSERT_TRUE(peer.acceptPeer(12));
  TEST_ASSERT_FALSE(peer.acceptPeer(13));
  const uint8_t hello[] = {0, 0, 244};
  peer.updateMTU(12, 247);
  TEST_ASSERT_FALSE(peer.receiveFrame(13, hello, 3));
  TEST_ASSERT_TRUE(peer.receiveFrame(12, hello, 3));
  peer.indicating = true;
  peer.completeIndication(13, false);
  TEST_ASSERT_TRUE(peer.indicating && !peer.invalid);
  peer.completeIndication(12, true);
  TEST_ASSERT_FALSE(peer.indicating || peer.invalid);
  peer.indicating = true;
  peer.completeIndication(12, false);
  TEST_ASSERT_TRUE(peer.invalid && !peer.indicating);
}

void test_closing_waits_for_release_and_reset_restores_mtu() {
  PeerLink peer;
  TEST_ASSERT_TRUE(peer.acceptPeer(3));
  peer.updateMTU(3, 247);
  TEST_ASSERT_TRUE(peer.beginClosing());
  peer.releasePeer(4);
  TEST_ASSERT_TRUE(peer.state == Link::Closing);
  TEST_ASSERT_FALSE(peer.acceptPeer(4));
  TEST_ASSERT_FALSE(peer.beginClosing());
  peer.releasePeer(3);
  TEST_ASSERT_TRUE(peer.state == Link::Reset);
  TEST_ASSERT_FALSE(peer.acceptPeer(4));
  peer.reset();
  TEST_ASSERT_TRUE(peer.acceptPeer(4));
  const uint8_t hello[] = {0, 0, 21};
  TEST_ASSERT_FALSE(peer.receiveFrame(4, hello, 3));
  TEST_ASSERT_TRUE(peer.invalid);
}

void test_new_peer_starts_without_prior_frames_or_confirmations() {
  PeerLink peer;
  const uint8_t hello[] = {0, 0, 20};
  const uint8_t data[] = {0, 1, 42};
  TEST_ASSERT_TRUE(peer.acceptPeer(3));
  TEST_ASSERT_TRUE(peer.receiveFrame(3, hello, sizeof(hello)));
  TEST_ASSERT_TRUE(peer.receiveFrame(3, data, sizeof(data)));
  peer.indicating = true;
  ++peer.sendSequence;
  peer.releasePeer(3);
  TEST_ASSERT_FALSE(peer.connected());
  peer.reset();
  TEST_ASSERT_TRUE(peer.acceptPeer(4));
  TEST_ASSERT_TRUE(peer.connected());
  TEST_ASSERT_FALSE(peer.indicating);
  TEST_ASSERT_EQUAL(1, peer.sendSequence);
  TEST_ASSERT_EQUAL(0, peer.mailbox.pending.used);
  TEST_ASSERT_TRUE(peer.receiveFrame(4, hello, sizeof(hello)));
  TEST_ASSERT_TRUE(peer.receiveFrame(4, data, sizeof(data)));
  peer.indicating = true;
  peer.completeIndication(3, false);
  peer.releasePeer(3);
  TEST_ASSERT_TRUE(peer.connected() && peer.indicating);
}

void test_deadline_includes_sixty_seconds_even_at_wrap() {
  TEST_ASSERT_FALSE(sessionExpired(40000, 99999));
  TEST_ASSERT_TRUE(sessionExpired(40000, 100000));
  TEST_ASSERT_FALSE(sessionExpired(UINT32_MAX, 59998));
  TEST_ASSERT_TRUE(sessionExpired(UINT32_MAX, 59999));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_framing_and_bounded_bursts);
  RUN_TEST(test_full_mailbox_preserves_bytes_and_sequence_on_overflow);
  RUN_TEST(test_sequence_cannot_wrap);
  RUN_TEST(test_only_the_live_peer_can_write_or_complete_an_indication);
  RUN_TEST(test_closing_waits_for_release_and_reset_restores_mtu);
  RUN_TEST(test_new_peer_starts_without_prior_frames_or_confirmations);
  RUN_TEST(test_deadline_includes_sixty_seconds_even_at_wrap);
  return UNITY_END();
}
