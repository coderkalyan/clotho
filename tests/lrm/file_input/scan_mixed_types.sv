// 21.3.4.3 with 6.12.1: a number read by %f into an integral variable is rounded;
// one read by %d into a real variable is converted.
module top;
  integer code, i;
  real r;
  initial begin
    code = $sscanf("2.5", "%f", i); $display("f to integer %0d %0d", code, i);
    code = $sscanf("-7", "%d", r);  $display("d to real %0d %f", code, r);
  end
endmodule
