// strcmp orders characters as unsigned codes, although a character read from
// a string is a signed byte.
module t;
  bit [7:0] v;
  string a, b;
  initial begin
    v = 8'he9;
    a = string'(v);
    b = "z";
    $display("greater=%b", a > b);
    $display("compare=%b", a.compare(b) > 0);
  end
endmodule
