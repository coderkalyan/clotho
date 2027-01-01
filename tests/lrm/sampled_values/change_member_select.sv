// 16.9.3: $rose and $fell look at the LSB of the operand; $changed and $stable
// look at its whole value. The operand is the member or the part-select, so
// other bits of the same variable have no effect.
module change_member_select;
  typedef struct packed {
    logic [3:0] a;
    logic       b;
    logic [2:0] c;
  } s_t;

  bit clk = 0;
  s_t s = '{a: 4'h0, b: 1'b0, c: 3'h0};
  logic [3:0] v = 4'b0000;

  bit a_rose, a_fell, a_changed, a_stable;
  bit v_rose, v_fell, v_changed;

  cover property (@(posedge clk) $rose(s.a))      a_rose = 1;
  cover property (@(posedge clk) $fell(s.a))      a_fell = 1;
  cover property (@(posedge clk) $changed(s.a))   a_changed = 1;
  cover property (@(posedge clk) $stable(s.a))    a_stable = 1;
  cover property (@(posedge clk) $rose(v[2:1]))    v_rose = 1;
  cover property (@(posedge clk) $fell(v[2:1]))    v_fell = 1;
  cover property (@(posedge clk) $changed(v[2:1])) v_changed = 1;

  task tick(input int n);
    #5 clk = 1;
    #5 $display("tick %0d: s.a rose=%b fell=%b changed=%b stable=%b | v[2:1] rose=%b fell=%b changed=%b",
                n, a_rose, a_fell, a_changed, a_stable, v_rose, v_fell, v_changed);
    {a_rose, a_fell, a_changed, a_stable, v_rose, v_fell, v_changed} = '0;
    clk = 0;
  endtask

  initial begin
    tick(1);
    s.a = 4'h2;             v = 4'b0001;
    tick(2);
    s.b = 1; s.c = 3'b111;  v = 4'b0010;
    tick(3);
    s.a = 4'h3;             v = 4'b0110;
    tick(4);
    s.a = 4'h4;             v = 4'b1100;
    tick(5);
    s.b = 0; s.c = 3'b000;  v = 4'b0100;
    tick(6);
  end
endmodule
