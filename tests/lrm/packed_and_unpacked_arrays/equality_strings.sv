module top;
  string a [2] = '{"ab", "cd"};
  string b [2];
  string c;
  initial begin
    c = "c";
    b[0] = "ab";
    b[1] = {c, "d"};
    $display("%b", a == b);
    b[1] = {c, "e"};
    $display("%b", a == b);
  end
endmodule
