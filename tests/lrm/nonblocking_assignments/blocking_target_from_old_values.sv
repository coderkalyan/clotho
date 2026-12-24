// 4.9.3: the values when the process resumes determine every target, so the index of
// an array element selects with its old value although the same assignment writes it.
module top;
  logic [1:0] i;
  logic [3:0] a [0:3];

  initial begin
    a = '{4'h0, 4'h0, 4'h0, 4'h0};
    i = 2'd1;
    {i, a[i]} = {2'd2, 4'hc};
    $display("i=%0d a=%h %h %h %h", i, a[0], a[1], a[2], a[3]);
  end
endmodule
