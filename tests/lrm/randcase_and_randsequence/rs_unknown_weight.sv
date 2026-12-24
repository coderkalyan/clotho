// 18.17.1: a weight with an x bit counts as zero as a whole, so its list is
// never generated.
module top;
  logic [3:0] unknown;
  int n[2];

  initial begin
    unknown = 4'b100x;
    repeat (50)
      randsequence (pick)
        pick : { n[0]++; } := unknown | { n[1]++; } := 1 ;
      endsequence
    $display("unknown %0d, other %0d", n[0], n[1]);
  end
endmodule
