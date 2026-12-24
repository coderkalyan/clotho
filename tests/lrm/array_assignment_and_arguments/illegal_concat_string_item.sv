module top;
  string s;
  byte q [$];
  initial begin
    q = {s};
  end
endmodule
