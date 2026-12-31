// The value and an element of an array in the set are compared in the wider of their types,
// as for any other member (11.4.13, 11.8.2): an element is not cut to the value's width.
module t;
  class C;
    rand bit [3:0] x;
    bit [7:0] s[2] = '{8'h13, 8'h05};
    constraint c { x inside {s}; }
  endclass

  C c = new;
  bit failed, wrong;

  initial begin
    repeat (40) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 5) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule
