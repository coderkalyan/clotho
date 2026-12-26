// A constraint that a guard eliminates creates no order. Only one branch counts in each call, so
// there is no circle (18.5.11, 18.5.12; completion-details, "What counts").
module t;
  class C;
    rand bit [3:0] x, y;
    bit forward;
    function bit [3:0] half(bit [3:0] v);
      return v / 2;
    endfunction
    constraint c {
      if (forward) x == half(y);
      else y == half(x);
    }
  endclass

  C c;
  int failures;
  bit wrong;

  initial begin
    c = new;
    c.forward = 1;
    repeat (100) begin
      if (c.randomize() != 1) failures++;
      if (c.x != c.y / 2) wrong = 1;
    end
    $display("forward: failures %0d, wrong %b", failures, wrong);
    c.forward = 0;
    repeat (100) begin
      if (c.randomize() != 1) failures++;
      if (c.y != c.x / 2) wrong = 1;
    end
    $display("backward: failures %0d, wrong %b", failures, wrong);
  end
endmodule
