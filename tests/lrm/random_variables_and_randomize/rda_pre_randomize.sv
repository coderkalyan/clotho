// 18.6.2: pre_randomize() runs before the new values are computed, so the
// elements drawn are those of the arrays as pre_randomize() leaves them.
module top;
  class C;
    rand int grows[];
    rand int shrinks[$];

    function void pre_randomize();
      grows = new[5];
      while (shrinks.size() > 1) void'(shrinks.pop_back());
    endfunction
  endclass

  C p = new;
  int ok, drawn_g, drawn_s;

  initial begin
    p.grows = new[2];
    repeat (4) p.shrinks.push_back(0);
    ok = p.randomize();
    foreach (p.grows[i]) if (p.grows[i] != 0) drawn_g++;
    foreach (p.shrinks[i]) if (p.shrinks[i] != 0) drawn_s++;
    $display("ok=%0d", ok);
    $display("grows: size=%0d drawn=%0d", p.grows.size(), drawn_g);
    $display("shrinks: size=%0d drawn=%0d", p.shrinks.size(), drawn_s);
  end
endmodule
