// The relative tolerance is A*B/100.0, in that order. 100*29/100.0 is exactly 29, whereas
// 100*(29/100.0) is slightly less in floating point and would be truncated to 28 (11.4.13).
module t;
  class C;
    rand int x;
    int want;
    constraint fixed { x == want; }
    constraint c { x inside {[100 +%- 29]}; }
  endclass

  C c;

  function automatic void try_value(int want);
    c.want = want;
    $display("%0d in range: %0d", want, c.randomize());
  endfunction

  initial begin
    c = new;
    try_value(70);
    try_value(71);
    try_value(129);
    try_value(130);
  end
endmodule
