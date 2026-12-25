module test;
  typedef union tagged { int Num; real Rat; } u_t;
  u_t u;
  int k = 3;

  initial begin
    u = tagged Rat k;
    $display("converted %0.2f", u.Rat);
    u = tagged Rat 2.5;
    if (u matches tagged Rat .x) $display("bound %0.2f", x);
    else $display("no match");
  end
endmodule
