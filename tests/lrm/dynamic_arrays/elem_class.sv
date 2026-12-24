// 7.5.1, Table 6-7: new[] makes null handles, not objects; an element is then
// constructed by itself.
module test;
  class item;
    int id;
    function new(int n);
      id = n;
    endfunction
  endclass
  item d[];
  initial begin
    d = new[2];
    $display("%b %b", d[0] == null, d[1] == null);
    d[1] = new(7);
    $display("%b %0d", d[0] == null, d[1].id);
  end
endmodule
