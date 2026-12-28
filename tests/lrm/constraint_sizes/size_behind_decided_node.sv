// A size is used only where a constraint in force reaches it through nodes that the random
// variables still decide. A node that state decides ends that: a false guard or a false term
// of && wherever it stands, the arm of a ?: that is not taken, a constraint that is true.
// The array then keeps its size (LRM 18.4, 18.5.12).
module top;
  class C;
    bit g;
    bit on = 1;
    rand bit [2:0] n;
    rand bit [7:0] a[$:9];
    rand bit [7:0] b[$:9];
    rand bit [7:0] c[$:9];
    rand bit [7:0] d[$:9];
    // A guard that is false inside a condition that random values decide.
    constraint nested { if (g && a.size() > 3 || n > 6) n == 7; else n < 3; }
    // A false term of && under ||.
    constraint term { (g && b.size() > 3) || n != 5; }
    // The arm of a ?: that is not taken.
    constraint arm { n <= (g ? c.size() : 7); }
    // A constraint that is true.
    constraint truth { on || d.size() == 9; }
  endclass

  C o;
  int fails, resized, high;

  initial begin
    o = new;
    o.a = '{1, 2, 3, 4, 5};
    o.b = '{1, 2, 3, 4, 5};
    o.c = '{1, 2, 3, 4, 5};
    o.d = '{1, 2, 3, 4, 5};
    repeat (100) begin
      if (o.randomize() != 1) fails++;
      if (o.a.size() != 5 || o.b.size() != 5 || o.c.size() != 5 || o.d.size() != 5) resized++;
      if (o.n >= 3 && o.n < 7) high++;
    end
    $display("fails=%0d resized=%0d high=%0d", fails, resized, high);
    o.g = 1;
    o.on = 0;
    resized = 0;
    repeat (100) begin
      o.a.delete();
      o.c.delete();
      if (o.randomize() != 1) fails++;
      if (o.a.size() > 3 && o.n != 7) fails++;
      if (o.b.size() <= 3 && o.n == 5) fails++;
      if (o.n > o.c.size()) fails++;
      if (o.d.size() != 9) fails++;
      if (o.a.size() != 0 || o.c.size() != 0) resized++;
    end
    $display("fails=%0d resized=%0d", fails, resized > 50);
  end
endmodule
