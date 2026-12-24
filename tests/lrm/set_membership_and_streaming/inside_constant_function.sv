// 11.4.13 with 13.4.3: inside gives the same result in a function evaluated at elaboration.
module top;
  function automatic bit member(int w);
    return w inside {4, 8};
  endfunction
  function automatic logic [4:0] relative_sweep();
    logic [4:0] r = 0;
    for (int x = 5; x <= 9; x++) r = {r[3:0], x inside {[7 +%- 25]}};
    return r;
  endfunction
  localparam bit HIT = member(8);
  localparam bit MISS = member(5);
  localparam logic [4:0] RELATIVE = relative_sweep();
  initial begin
    $display("values %b %b", HIT, MISS);
    $display("relative tolerance %b", RELATIVE);
  end
endmodule
