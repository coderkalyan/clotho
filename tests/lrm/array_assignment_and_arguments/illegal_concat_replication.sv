module top;
  int x;
  int a [3];
  initial begin
    a = {3{x}};
  end
endmodule
