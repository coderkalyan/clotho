// 11.4.13: strings match by == and fall in ranges by lexicographic order.
module top;
  string s;
  task check(string v);
    s = v;
    $display("%s: value %b range %b", s, s inside {"b", "zoo"}, s inside {["a rock":"hard place"]});
  endtask
  initial begin
    check("a");
    check("a rock");
    check("b");
    check("hard place");
    check("hard places");
    check("zoo");
  end
endmodule
