// 18.13.3: the seed of srandom has no default, so it cannot be omitted.
module top;
  process p;
  initial begin
    p = process::self();
    p.srandom();
    $display("seeded");
  end
endmodule
