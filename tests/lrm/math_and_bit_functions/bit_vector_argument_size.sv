// 20.9: the bits counted are those of the expression at its own size, neither
// extended to 32 bits nor cut to 64.
module top;
  logic [3:0] v;
  logic signed [3:0] s;
  logic [129:0] w;
  initial begin
    v = 4'b0011;
    $display("inverted %0d", $countones(~v));
    s = 4'b1000;
    $display("negative onehot %b", $onehot(s));
    w = '1;
    $display("wide ones %0d", $countones(w));
    w[129] = 1'bx;
    $display("wide unknown %b", $isunknown(w));
    w = 130'b1 << 129;
    $display("wide onehot %b", $onehot(w));
  end
endmodule
