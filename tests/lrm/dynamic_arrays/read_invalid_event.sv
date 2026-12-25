// 7.4.5, Tables 6-7 and 7-1: a nonexistent event element reads null, unlike a new
// element, which is a new event.
module test;
  event e[];
  int i;
  initial begin
    e = new[1];
    i = 1;
    $display("%b %b", e[0] == null, e[i] == null);
  end
endmodule
