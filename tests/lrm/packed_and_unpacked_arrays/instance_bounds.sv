module store #(parameter int LO = 0, parameter int N = 4) ();
  logic [7:0] a [LO:LO + N - 1];
  int i;
  initial begin
    for (i = LO; i < LO + N; i++) a[i] = 8'hA5;
    #(1 + LO);
    $write("%0d:", LO);
    for (i = 2; i <= 5; i++) $write(" %h", a[i]);
    $display("");
  end
endmodule

module top;
  store #(.LO(0)) s0 ();
  store #(.LO(4)) s4 ();
endmodule
