// 11.4.3, 11.3.4, 11.8.1, 6.11.2: base and exponent each keep their own sign,
// and either can make the result x, for every pair of bit, bit signed, logic
// and logic signed. An x result becomes 0 in a 2-state target. Each wrong result
// is printed with its pair; a conforming run prints only the totals.
`define PAIR(LABEL, B, E, WANT) \
    check(LABEL, B ** E, WANT); \
    t2 = B ** E; \
    w2 = WANT; \
    check({"to a bit target, ", LABEL}, t2, w2);

module kinds #(parameter int BW = 8, parameter int EW = 1, parameter int ORDER = 1) ();
  bit          [BW-1:0] b2, t2, w2;
  bit   signed [BW-1:0] b2s;
  logic        [BW-1:0] b4;
  logic signed [BW-1:0] b4s;
  bit          [EW-1:0] e2;
  bit   signed [EW-1:0] e2s;
  logic        [EW-1:0] e4;
  logic signed [EW-1:0] e4s;
  logic        [BW-1:0] three;
  string round;
  int errors = 0;

  task automatic check(input string pair, input logic [BW-1:0] got,
                       input logic [BW-1:0] want);
    if (got !== want) begin
      errors++;
      $display("%0d-bit base, %0d-bit exponent, %s, %s: %h, not %h",
               BW, EW, round, pair, got, want);
    end
  endtask

  task automatic set_base(input logic [BW-1:0] value);
    b2 = value;
    b2s = value;
    b4 = value;
    b4s = value;
  endtask

  // want_su is the result for a signed base and an unsigned exponent
  task automatic two_state_exponents(
      input logic [BW-1:0] want_ss, input logic [BW-1:0] want_su,
      input logic [BW-1:0] want_us, input logic [BW-1:0] want_uu);
    `PAIR("bit ** bit", b2, e2, want_uu)
    `PAIR("bit ** bit signed", b2, e2s, want_us)
    `PAIR("bit signed ** bit", b2s, e2, want_su)
    `PAIR("bit signed ** bit signed", b2s, e2s, want_ss)
    `PAIR("logic ** bit", b4, e2, want_uu)
    `PAIR("logic ** bit signed", b4, e2s, want_us)
    `PAIR("logic signed ** bit", b4s, e2, want_su)
    `PAIR("logic signed ** bit signed", b4s, e2s, want_ss)
  endtask

  task automatic four_state_exponents(
      input logic [BW-1:0] want_ss, input logic [BW-1:0] want_su,
      input logic [BW-1:0] want_us, input logic [BW-1:0] want_uu);
    `PAIR("bit ** logic", b2, e4, want_uu)
    `PAIR("bit ** logic signed", b2, e4s, want_us)
    `PAIR("bit signed ** logic", b2s, e4, want_su)
    `PAIR("bit signed ** logic signed", b2s, e4s, want_ss)
    `PAIR("logic ** logic", b4, e4, want_uu)
    `PAIR("logic ** logic signed", b4, e4s, want_us)
    `PAIR("logic signed ** logic", b4s, e4, want_su)
    `PAIR("logic signed ** logic signed", b4s, e4s, want_ss)
  endtask

  initial begin
    #ORDER;
    // all ones: -1 when signed, an odd positive number when not
    e2 = '1;
    e2s = '1;
    e4 = '1;
    e4s = '1;

    round = "base all ones";
    set_base('1);
    two_state_exponents('1, '1, '0, '1);
    four_state_exponents('1, '1, '0, '1);

    round = "base 0";
    set_base('0);
    two_state_exponents('x, '0, 'x, '0);
    four_state_exponents('x, '0, 'x, '0);

    // 3 ** (2**70 - 1) is the inverse of 3 modulo 256, which is ab
    if (EW == 1 || BW == 8) begin
      round = "base 3";
      three = (EW == 1) ? 8'h03 : 8'hab;
      set_base(3);
      two_state_exponents('0, three, '0, three);
      four_state_exponents('0, three, '0, three);
    end

    round = "base 3, x in the exponent";
    set_base(3);
    e4[0] = 1'bx;
    e4s[0] = 1'bx;
    four_state_exponents('x, 'x, 'x, 'x);

    $display("%0d-bit base, %0d-bit exponent: %0d errors", BW, EW, errors);
  end
endmodule

module test;
  kinds #(.BW(8),   .EW(1),  .ORDER(1)) k8_1 ();
  kinds #(.BW(65),  .EW(1),  .ORDER(2)) k65_1 ();
  kinds #(.BW(8),   .EW(70), .ORDER(3)) k8_70 ();
  kinds #(.BW(200), .EW(70), .ORDER(4)) k200_70 ();
endmodule
