module top;
  int b [2];
  int a [2];
  initial begin
    a = {b, 1};
  end
endmodule
