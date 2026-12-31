// $ in a set over an enum is the lowest or highest value of the base type (11.4.13, 6.19.4), in a
// procedural inside and in a constraint.
module t;
  typedef enum bit [3:0] {A, B, C} letter;

  class Within;
    rand letter e;
    constraint c { e inside {[B:$]}; }
  endclass

  Within w;
  letter p;
  int of_w[3];
  bit failed;

  initial begin
    p = C;
    $display("procedural: %b %b", p inside {[B:$]}, p inside {[$:B]});
    w = new;
    repeat (200) begin
      if (w.randomize() != 1) failed = 1;
      of_w[w.e]++;
    end
    if (failed) $display("a call failed");
    $display("inside: %0d %0d %0d", of_w[0] > 0, of_w[1] > 0, of_w[2] > 0);
  end
endmodule
