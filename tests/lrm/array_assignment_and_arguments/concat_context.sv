module top;
  string s;
  string hello;
  string sa [2];
  byte b;
  byte ba [2];
  initial begin
    hello = "hello";
    s = {hello, " world"};
    sa = {hello, " world"};
    $display("s=<%s> sa[0]=<%s> sa[1]=<%s>", s, sa[0], sa[1]);
    b = {4'h6, 4'hf};
    ba = {4'h6, 4'hf};
    $display("b=%h ba[0]=%h ba[1]=%h", b, ba[0], ba[1]);
    $finish;
  end
endmodule
