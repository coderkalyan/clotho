// 18.5.7.1: a random index into a row that the loop index selects reads that row.
// Every element of the three rows differs.
class C;
  rand bit [1:0] x;
  rand bit [7:0] y[3];
  bit [7:0] t[3][4];
  function new(); foreach (t[i,j]) t[i][j] = 8'(i*16 + j); endfunction
  constraint c { foreach (y[i]) y[i] == t[i][x]; }
endclass
module m; C c; int bad; initial begin
  c = new;
  repeat (100) begin
    if (!c.randomize()) bad++;
    foreach (c.y[i]) if (c.y[i] != c.t[i][c.x]) bad++;
  end
  $display("bad=%0d", bad);
end endmodule
