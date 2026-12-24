// An always_comb procedure that disables its outermost block still runs again on
// the next change of its inputs (9.6.2, 9.2.2.2).
module top;
  logic en = 0;
  logic a = 1;
  logic y;

  always_comb begin : calc
    y = 0;
    if (!en)
      disable calc;
    y = a;
  end

  initial begin
    #1 $display("en=%b y=%b", en, y);
    en = 1;
    #1 $display("en=%b y=%b", en, y);
    en = 0;
    #1 $display("en=%b y=%b", en, y);
  end
endmodule
