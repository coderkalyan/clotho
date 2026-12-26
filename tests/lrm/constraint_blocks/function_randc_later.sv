// randc variables are solved first only within each priority. The rand argument y is solved
// before the randc variable x, so x always has a value that fits (18.5.11).
module t;
  class C;
    randc bit [1:0] x;
    rand bit [1:0] y;
    function bit [1:0] same(bit [1:0] v);
      return v;
    endfunction
    constraint c {
      x == same(y);
      y == 2;
    }
  endclass

  C c;
  int failures;
  bit wrong;

  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failures++;
      if (c.x != 2 || c.y != 2) wrong = 1;
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
  end
endmodule
