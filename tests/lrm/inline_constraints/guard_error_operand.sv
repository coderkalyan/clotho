// In a guard, FALSE && ERROR is FALSE and TRUE || ERROR is TRUE, also if the operand with
// the error comes first. The access through the caller's null handle is then no error
// (18.5.12, figure 18-3, 18.7).
module t;
  class Cfg;
    int lim = 10;
  endclass

  class C;
    rand bit [15:0] x;
  endclass

  C c;
  Cfg cfg;
  int ret;

  initial begin
    c = new;
    repeat (2) begin
      ret = c.randomize() with {
        x inside {3, 4};
        (cfg.lim > 5 && cfg != null) -> x == 3;
        cfg == null -> x == 4;
      };
      $display("&&: %0d, %0d", ret, c.x);
      ret = c.randomize() with { (cfg.lim > 5 || cfg == null) -> x == 6; };
      $display("||: %0d, %0d", ret, c.x);
      cfg = new;
    end
  end
endmodule
