// 10.4.2: a concatenation target is split when the update is performed, but an
// index inside it was fixed when the statement executed.
module top;
  logic [1:0] i;
  logic [3:0] a [0:3];

  initial begin
    a = '{4'h0, 4'h0, 4'h0, 4'h0};
    i = 2'd1;
    {i, a[i]} <= {2'd2, 4'hc};
    $display("before i=%0d a=%h %h %h %h", i, a[0], a[1], a[2], a[3]);
    #1 $display("after i=%0d a=%h %h %h %h", i, a[0], a[1], a[2], a[3]);
  end
endmodule
