module test;
  typedef union tagged { int Num; chandle Handle; } u_t;
  u_t u;

  initial begin
    u = tagged Handle null;
    if (u.Handle == null) $display("null");
    else $display("not null");
    u = tagged Num 5;
    $display("Num %0d", u.Num);
  end
endmodule
