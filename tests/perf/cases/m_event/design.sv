// m_event: named-event ping-pong between two processes (tier 1 micro).
//
// Three pairs of processes run one after another (START offsets), ROUNDS round trips each:
//   MODE 0: initiator `@pong`,                responder `@ping`
//   MODE 1: initiator `wait(pong.triggered)`, responder `wait(ping.triggered)`
//   MODE 2: initiator `@pong`,                responder `wait(ping.triggered)`
// One round trip = `->ping`, responder wakes, #1, `->pong`, initiator wakes, folds the
// payload into a checksum, bumps trips, #1. The #1 delays are what make the case race-free:
// by LRM 4.7 a process may be interleaved at any point, so a zero-delay `->ping; @pong`
// against `@ping; ->pong` could lose the wakeup; with the delay the waiter has always been
// blocked for a full time step before the trigger. A trigger is therefore never lost, and
// the expected values are exact (ref.py). The unit of work is one round trip (a
// transaction): `tick` flips once per trip, each flip in its own time step.
module pingpong #(
    parameter int MODE = 0,
    parameter int ROUNDS = 1,
    parameter int START = 1
) (
    output int trips,
    output bit done,
    output bit [31:0] acc
);
  event ping, pong;
  bit [31:0] ping_data, pong_data;

  initial begin
    acc = MODE + 1;
    trips = 0;
    done = 1'b0;
  end

  // initiator
  initial begin
    #START;
    for (int i = 0; i < ROUNDS; i++) begin
      ping_data = i * 7 + 1;
      ->ping;
      if (MODE == 1) wait (pong.triggered);
      else @pong;
      acc = acc * 31 + pong_data;
      trips = trips + 1;
      #1;
    end
    done = 1'b1;
  end

  // responder
  initial begin
    for (int i = 0; i < ROUNDS; i++) begin
      if (MODE == 0) @ping;
      else wait (ping.triggered);
      #1;
      pong_data = ping_data * 3 + 5;
      ->pong;
    end
  end
endmodule

module top;
  localparam int ROUNDS = 10000000;
  localparam int SPAN = 2 * ROUNDS + 2;  // time units one pair occupies

  int ta, tb, tc;
  bit da, db, dc;
  bit [31:0] xa, xb, xc;

  pingpong #(.MODE(0), .ROUNDS(ROUNDS), .START(1)) pa (.trips(ta), .done(da), .acc(xa));
  pingpong #(.MODE(1), .ROUNDS(ROUNDS), .START(1 + SPAN)) pb (.trips(tb), .done(db), .acc(xb));
  pingpong #(.MODE(2), .ROUNDS(ROUNDS), .START(1 + 2 * SPAN)) pc (.trips(tc), .done(dc), .acc(xc));

  // Transaction tick: one flip per completed round trip (trips of exactly one pair
  // change per time step), in its own time step.
  reg tick = 1'b0;
  always @(ta or tb or tc) tick = ~tick;

`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));
`endif

  initial begin
    wait (da && db && dc);
    $display("m_event trips=%0d acc=%08x %08x %08x", ta + tb + tc, xa, xb, xc);
    $finish;
  end
endmodule
