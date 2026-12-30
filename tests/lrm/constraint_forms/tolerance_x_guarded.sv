// A false state guard eliminates a constraint, so that an x in the center of a tolerance
// range generates no error (18.5.12).
module t;
  class C;
    rand int x;
    integer a;
    bit on;
    constraint absolute { on -> x inside {[a +/- 1]}; }
    constraint relative { if (on) x inside {[a +%- 10]}; }
  endclass

  C c;

  initial begin
    c = new;
    c.a = 'x;
    c.on = 0;
    $display("returned %0d", c.randomize());
  end
endmodule
