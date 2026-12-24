// 28.12.1 to 28.12.3: two drivers of a wire with every pair of values 0, 1 and x and every
// pair of driving strengths. The expected value is computed from the ranges of strength
// levels, written as -7 (Su0) to 7 (Su1).
// The line "equal opposite level" rests on a ruling: a level of the x driver that is equal to
// that of the known driver and of the opposite value conflicts by 28.12.2, although 28.12.3
// b) read alone removes it.
module top;
  logic a, b;
  wire [255:0] got;

  // Driver a has the strengths i / 16 and driver b the strengths i % 16. In such a number n,
  // n / 4 is strength0 and n % 4 is strength1: 0 weak, 1 pull, 2 strong, 3 supply.
  for (genvar i = 0; i < 256; i++) begin : g
    wire w;
    case (i / 16)
      0: assign (weak0, weak1) w = a;
      1: assign (weak0, pull1) w = a;
      2: assign (weak0, strong1) w = a;
      3: assign (weak0, supply1) w = a;
      4: assign (pull0, weak1) w = a;
      5: assign (pull0, pull1) w = a;
      6: assign (pull0, strong1) w = a;
      7: assign (pull0, supply1) w = a;
      8: assign (strong0, weak1) w = a;
      9: assign (strong0, pull1) w = a;
      10: assign (strong0, strong1) w = a;
      11: assign (strong0, supply1) w = a;
      12: assign (supply0, weak1) w = a;
      13: assign (supply0, pull1) w = a;
      14: assign (supply0, strong1) w = a;
      15: assign (supply0, supply1) w = a;
    endcase
    case (i % 16)
      0: assign (weak0, weak1) w = b;
      1: assign (weak0, pull1) w = b;
      2: assign (weak0, strong1) w = b;
      3: assign (weak0, supply1) w = b;
      4: assign (pull0, weak1) w = b;
      5: assign (pull0, pull1) w = b;
      6: assign (pull0, strong1) w = b;
      7: assign (pull0, supply1) w = b;
      8: assign (strong0, weak1) w = b;
      9: assign (strong0, pull1) w = b;
      10: assign (strong0, strong1) w = b;
      11: assign (strong0, supply1) w = b;
      12: assign (supply0, weak1) w = b;
      13: assign (supply0, pull1) w = b;
      14: assign (supply0, strong1) w = b;
      15: assign (supply0, supply1) w = b;
    endcase
    assign got[i] = w;
  end

  // Table 28-7.
  function automatic int level(input int k);
    case (k)
      0: return 3;
      1: return 5;
      2: return 6;
      default: return 7;
    endcase
  endfunction

  function automatic int abs(input int n);
    return n < 0 ? -n : n;
  endfunction

  // The strength levels of a driver of value v: one level for 0 and 1, a range for x.
  function automatic void levels(input logic v, input int n, output int lo, output int hi);
    lo = -level(n / 4);
    hi = level(n % 4);
    if (v === 1'b0) hi = lo;
    if (v === 1'b1) lo = hi;
  endfunction

  // 28.12.3: the range xlo to xhi with a known signal of level u. What remains of the range
  // and u are the ends of the result; a gap between them is filled.
  function automatic void with_known(input int xlo, input int xhi, input int u,
                                     output int lo, output int hi);
    lo = u;
    hi = u;
    for (int l = xlo; l <= xhi; l++)
      if (abs(l) > abs(u) || l == -u) begin
        if (l < lo) lo = l;
        if (l > hi) hi = l;
      end
  endfunction

  function automatic logic expected(input logic va, input int na, input logic vb, input int nb);
    int alo, ahi, blo, bhi, lo, hi;
    levels(va, na, alo, ahi);
    levels(vb, nb, blo, bhi);
    if (alo == ahi && blo == bhi && abs(alo) != abs(blo)) begin
      // 28.12.1: the stronger signal.
      lo = abs(alo) > abs(blo) ? alo : blo;
      hi = lo;
    end else if (alo == ahi && blo != bhi) begin
      with_known(blo, bhi, alo, lo, hi);
    end else if (blo == bhi && alo != ahi) begin
      with_known(alo, ahi, blo, lo, hi);
    end else begin
      // 28.12.1 and 28.12.2: two known signals of equal strength, or two ranges. The result
      // reaches from the lower end to the higher.
      lo = alo < blo ? alo : blo;
      hi = ahi > bhi ? ahi : bhi;
    end
    // 28.11: known only when all levels are in one part of the scale.
    if (hi < 0) return 1'b0;
    if (lo > 0) return 1'b1;
    return 1'bx;
  endfunction

  // 0 both known, 1 to 3 one x, 4 both x.
  function automatic int kind_of(input logic va, input int na, input logic vb, input int nb);
    logic known;
    int nk, nx, same, opposite;
    if (va !== 1'bx && vb !== 1'bx) return 0;
    if (va === 1'bx && vb === 1'bx) return 4;
    if (va === 1'bx) begin
      known = vb;
      nk = nb;
      nx = na;
    end else begin
      known = va;
      nk = na;
      nx = nb;
    end
    same = known ? nk % 4 : nk / 4;
    opposite = known ? nx / 4 : nx % 4;
    if (same == opposite) return 1;
    if (nx / 4 == nx % 4) return 2;
    return 3;
  endfunction

  logic [2:0] values = 3'bx10;
  int wrong [5];
  int tried [5];
  int k;

  initial begin
    for (int p = 0; p < 3; p++)
      for (int q = 0; q < 3; q++) begin
        a = values[p];
        b = values[q];
        #1;
        for (int i = 0; i < 256; i++) begin
          k = kind_of(a, i / 16, b, i % 16);
          tried[k]++;
          if (got[i] !== expected(a, i / 16, b, i % 16)) wrong[k]++;
        end
      end
    $display("both known: %0d wrong of %0d", wrong[0], tried[0]);
    $display("one x, equal opposite level: %0d wrong of %0d", wrong[1], tried[1]);
    $display("one x of equal strengths: %0d wrong of %0d", wrong[2], tried[2]);
    $display("one x of unequal strengths: %0d wrong of %0d", wrong[3], tried[3]);
    $display("both x: %0d wrong of %0d", wrong[4], tried[4]);
    $display("all: %0d wrong of %0d",
             wrong[0] + wrong[1] + wrong[2] + wrong[3] + wrong[4],
             tried[0] + tried[1] + tried[2] + tried[3] + tried[4]);
  end
endmodule
