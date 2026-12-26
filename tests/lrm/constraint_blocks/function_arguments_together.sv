// y and w are both arguments, so y < w has only variables of the higher priority. It is solved
// with them, and no call fails (18.5.11).
module t;
  class C;
    rand bit [3:0] x, y, z;
    rand bit [2:0] w;
    function bit [3:0] same(bit [3:0] v);
      return v;
    endfunction
    constraint c {
      y inside {2, 4, 8};
      y < w;
      x == same(y);
      z == same(w);
    }
  endclass

  C c;
  int failures;
  bit values_ok;

  initial begin
    c = new;
    values_ok = 1;
    repeat (1000) begin
      if (c.randomize() != 1) failures++;
      else if (c.y >= c.w || c.x != c.y || c.z != c.w) values_ok = 0;
    end
    $display("failures: %0d", failures);
    $display("values: %s", values_ok ? "ok" : "wrong");
  end
endmodule
