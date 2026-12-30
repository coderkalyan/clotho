// 18.4: every element of a rand dynamic array is randomized over its whole
// range, and an array without a size constraint is not resized.
module top;
  class C;
    rand bit [7:0] d[];
    rand bit [7:0] lit[];
  endclass

  C p = new;
  bit [7:0] d1[], d0[], lit1[], lit0[];
  int oks, sizes, full;

  initial begin
    p.d = new[5];
    p.lit = '{8'd1, 8'd2, 8'd3};
    d1 = new[5];
    d0 = new[5];
    lit1 = new[3];
    lit0 = new[3];

    // Over 64 calls, every bit of every element is 1 at least once and
    // 0 at least once.
    repeat (64) begin
      oks += p.randomize();
      if (p.d.size() == 5 && p.lit.size() == 3) sizes++;
      for (int i = 0; i < 5; i++) begin
        d1[i] |= p.d[i];
        d0[i] |= ~p.d[i];
      end
      for (int i = 0; i < 3; i++) begin
        lit1[i] |= p.lit[i];
        lit0[i] |= ~p.lit[i];
      end
    end
    $display("oks=%0d sizes=%0d", oks, sizes);

    full = 0;
    for (int i = 0; i < 5; i++) if ((d1[i] & d0[i]) == 8'hff) full++;
    $display("new[5]: full=%0d", full);
    full = 0;
    for (int i = 0; i < 3; i++) if ((lit1[i] & lit0[i]) == 8'hff) full++;
    $display("literal: full=%0d", full);
  end
endmodule
