// An x condition of `?:`, read from state, is an error of the whole constraint, whatever the arms are
// (LRM 11.4.7, 18.3, 18.5.12). The call fails.
module t;
  class NoCondition;
    rand bit [3:0] y;
    logic s = 1'bx;
    constraint c { y == (s ? 4'd3 : 4'd3); }
  endclass

  class NoConditionRandomArms;
    rand bit [3:0] y, z;
    logic s = 1'bx;
    constraint c { y == (s ? z : z); z == 3; }
  endclass

  NoCondition a = new;
  NoConditionRandomArms b = new;
  int ok;

  initial begin
    ok = a.randomize();
    $display("no condition %0d", ok);
    ok = b.randomize();
    $display("no condition, random arms %0d", ok);
  end
endmodule
