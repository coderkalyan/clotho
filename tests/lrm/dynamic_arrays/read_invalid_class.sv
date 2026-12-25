// 7.4.5, Table 7-1: a nonexistent class element reads null.
module test;
  class item;
    int id;
  endclass
  item d[];
  int i;
  initial begin
    d = new[1];
    d[0] = new;
    i = 1;
    $display("%b %b", d[0] == null, d[i] == null);
  end
endmodule
