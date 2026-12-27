// An index outside a state array that no connective discards is an evaluation error (18.5.12,
// 7.4.5): randomize() returns 0, changes nothing and reports. Here the element is compared with 1.
class Unmasked;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { a[k] == 1; }
endclass

module t;
  Unmasked u = new;
  int ok;

  initial begin
    u.y = 7;
    ok = u.randomize();
    $display("unmasked %0d y=%0d", ok, u.y);
  end
endmodule
