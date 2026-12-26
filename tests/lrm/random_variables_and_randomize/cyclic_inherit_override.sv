// An inherited randc variable cycles over the values permitted by the derived
// class's constraint, also when randomized through a base class handle.
module t;
  class B;
    randc bit [9:0] x;
    constraint set { x < 4; }
  endclass

  class D extends B;
    constraint set { x inside {5, 9, 700}; }
  endclass

  B h;
  D d;
  bit [1023:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    d = new;
    h = d;
    repeat (50) begin
      seen = '0;
      repeat (3) begin
        void'(h.randomize());
        seen[h.x] = 1;
      end
      if (!(seen[5] && seen[9] && seen[700])) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
