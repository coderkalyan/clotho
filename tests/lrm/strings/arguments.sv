// String arguments are copied in and out, and a function can return a string.
module t;
  string s, o, io, r;
  function automatic string f(input string a, output string b, inout string c);
    a[0] = "X";
    b = {a, "1"};
    c = {c, c};
    return {a, "2"};
  endfunction
  initial begin
    s = "0123456789012345678901234567890123456789";
    o = "old";
    io = "xy";
    r = f(s, o, io);
    $display("input [%s]", s);
    $display("output [%s]", o);
    $display("inout [%s]", io);
    $display("result [%s]", r);
  end
endmodule
