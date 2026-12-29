// An error in an index of a dotted name is that index's own: it does not send the name to
// the caller, whose cfg takes the index (18.7).
module t;
  class Cfg;
    int max;
  endclass
  class C;
    rand int x;
    Cfg cfg[2];
  endclass

  C c;
  Cfg cfg[string];
  string key;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { x == cfg[key].max; });
  end
endmodule
