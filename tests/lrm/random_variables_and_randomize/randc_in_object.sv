// 18.4, 18.4.2: a randc variable has one cycle, whether it is reached through a
// containing object or its own object is randomized.
class Child;
  randc bit [3:0] c;
endclass

class Parent;
  rand Child child = new;
endclass

module top;
  Parent p = new;
  bit [15:0] seen;
  int ok;

  initial begin
    repeat (8) begin
      ok += p.randomize();
      seen[p.child.c] = 1;
    end
    $display("through the parent: ok=%0d values=%0d", ok, $countones(seen));
    repeat (8) begin
      ok += p.child.randomize();
      seen[p.child.c] = 1;
    end
    $display("then directly: ok=%0d values=%0d", ok, $countones(seen));
  end
endmodule
