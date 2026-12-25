module test;
  typedef union tagged { void A; } u_t;
  u_t x;

  initial begin
    x = tagged A;
    if (x matches tagged A) $display("A");
    else $display("no match");
  end
endmodule
