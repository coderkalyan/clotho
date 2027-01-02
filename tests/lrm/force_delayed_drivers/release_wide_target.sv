// A delayed target wider than a machine word: a release shows every bit of what the
// assignment has delivered, and a change in the upper words is a change.
module top;
  logic [199:0] a, v;
  assign #5 v = a;
  initial begin
    a = 200'h5;
    #10 force v = '1;
    #10 a[131:128] = 4'hc;
    #10 release v;
    #1  $display("%h %h", v[131:128], v[3:0]);
    $finish;
  end
endmodule
