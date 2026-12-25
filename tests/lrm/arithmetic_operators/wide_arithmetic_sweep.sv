// 11.4.3, 11.6.1, 11.3.4: * / % at widths around word boundaries. For every pair
// of corner values the product equals shift-and-add, q * b + r gives a back, r is
// smaller than b, and a signed r is zero or has the sign of a. The signed pairs
// include the most negative value divided by -1. The same values held in
// 2-state operands give the same results.
module sweep #(parameter int W = 65, parameter int ORDER = 1) ();
  logic        [W-1:0] c [7];
  logic        [W-1:0] a, b, p, q, r, sum, mr, mb;
  logic signed [W-1:0] sa, sb, sq, sr;
  bit          [W-1:0] a2, b2;
  bit   signed [W-1:0] sa2, sb2;
  logic ok;
  int bad_product = 0, bad_unsigned = 0, bad_signed = 0, bad_two_state = 0;
  initial begin
    #ORDER;
    c[0] = 1;
    c[1] = 3;
    c[2] = '1;
    c[3] = '0;
    c[3][W-1] = 1'b1;
    c[4] = ~c[3];
    c[5] = 64'hffff_ffff_ffff_ffff;
    c[6] = '0;
    c[6][64] = 1'b1;
    c[6][0] = 1'b1;
    for (int i = 0; i < 7; i++)
      for (int j = 0; j < 7; j++) begin
        a = c[i];
        b = c[j];
        sum = '0;
        for (int k = 0; k < W; k++)
          if (b[k]) sum = sum + (a << k);
        p = a * b;
        if (p !== sum) bad_product++;

        q = a / b;
        r = a % b;
        ok = ((q * b + r) === a) && (r < b);
        if (ok !== 1'b1) bad_unsigned++;

        sa = a;
        sb = b;
        sq = sa / sb;
        sr = sa % sb;
        mr = sr[W-1] ? -sr : sr;
        mb = sb[W-1] ? -sb : sb;
        ok = ((sq * sb + sr) === sa) && (mr < mb)
             && ((mr == 0) || (sr[W-1] == sa[W-1]));
        if (ok !== 1'b1) bad_signed++;

        // each === has operands of one sign, so it does not change the operator
        a2 = a;
        b2 = b;
        sa2 = a;
        sb2 = b;
        ok = ((a2 * b2) === p) && ((a2 / b2) === q) && ((a2 % b2) === r)
             && ((sa2 * sb2) === $signed(p)) && ((sa2 / sb2) === sq)
             && ((sa2 % sb2) === sr);
        if (ok !== 1'b1) bad_two_state++;
      end
    $display("%0d bits, errors: product %0d, unsigned / %% %0d, signed / %% %0d, 2-state %0d",
             W, bad_product, bad_unsigned, bad_signed, bad_two_state);
  end
endmodule

module test;
  sweep #(.W(65),   .ORDER(1)) w65 ();
  sweep #(.W(128),  .ORDER(2)) w128 ();
  sweep #(.W(129),  .ORDER(3)) w129 ();
  sweep #(.W(192),  .ORDER(4)) w192 ();
  sweep #(.W(193),  .ORDER(5)) w193 ();
  sweep #(.W(256),  .ORDER(6)) w256 ();
  sweep #(.W(1000), .ORDER(7)) w1000 ();
endmodule
