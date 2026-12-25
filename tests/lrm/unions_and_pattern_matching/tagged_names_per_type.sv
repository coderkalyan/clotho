module test;
  typedef union tagged packed { void Empty; int Valid; } first_t;
  typedef union tagged packed { int Valid; void Empty; } second_t;
  int Valid = 1;
  first_t f;
  second_t s;

  initial begin
    f = tagged Valid 8;
    s = tagged Valid Valid;
    $display("f %0d s %0d", f.Valid, s.Valid);
    f = tagged Empty;
    if (f matches tagged Empty) $display("f Empty");
    else $display("f not Empty");
    if (s matches tagged Empty) $display("s Empty");
    else $display("s not Empty");
  end
endmodule
