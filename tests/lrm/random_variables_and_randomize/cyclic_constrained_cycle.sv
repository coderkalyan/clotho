// Under a constraint the cycle runs over the permitted values only.
module t;
  class C;
    randc bit [7:0] x;
    constraint some { x inside {3, 70, 200}; }
  endclass

  C c;
  bit [255:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      seen = '0;
      repeat (3) begin
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (!(seen[3] && seen[70] && seen[200])) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
