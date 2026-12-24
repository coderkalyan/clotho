// 11.3.6: an assignment to a string yields a string.
module top;
  string s, t;
  initial begin
    t = {(s = "ab"), "cd"};
    $display("s=%s t=%s", s, t);
  end
endmodule
