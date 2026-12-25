// Characters are 2-state, so x bits become 0 in a cast to string; a character
// that becomes zero is removed.
module t;
  logic [15:0] w;
  logic [7:0] b;
  string s;
  initial begin
    w = 16'bxxxxxxxx_01000001;
    s = string'(w);
    $display("whole character [%s] %0d", s, s.len());
    b = 8'b0100000x;
    s = string'(b);
    $display("one bit [%s] %0d", s, s.len());
  end
endmodule
