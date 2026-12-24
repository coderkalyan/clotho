// 18.13.3: the legal form of srandom_no_seed_illegal, which differs in line 6.
module top;
  process p;
  initial begin
    p = process::self();
    p.srandom(1);
    $display("seeded");
  end
endmodule
