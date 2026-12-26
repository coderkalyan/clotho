// A weight that depends on m does not order m before x, so solve x before m is no circle. The
// value 1 is excluded where its weight is 0, that is where m is 0 (18.5.3, 18.5.9; request:
// ruling on random weights).
module t;
  class C;
    rand bit m, x;
    constraint c { x dist {0 := 1, 1 := m}; }
    constraint order { solve x before m; }
  endclass

  C c;
  bit failed, excluded_seen;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x == 1 && c.m == 0) excluded_seen = 1;
    end
    if (failed) $display("order: wrong");
    else $display("order: ok");
    if (excluded_seen) $display("weight 0: wrong");
    else $display("weight 0: ok");
  end
endmodule
