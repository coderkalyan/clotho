module test;
  typedef union tagged packed { void None; byte Byte; int Valid; } u_t;
  u_t a, b;
  bit z;

  initial begin
    a = tagged Byte 8'shab;
    $display("Byte %h", a.Byte);
    a = tagged Valid (23+34);
    $display("Valid %0d", a.Valid);
    a.Valid = 7;
    a.Valid += 1;
    $display("Valid %0d", a.Valid);
    {a.Valid, z} = 33'h5;
    $display("Valid %0d z %b", a.Valid, z);
    if (a matches tagged Valid .*) $display("tag kept");
    else $display("tag lost");
    b = a;
    $display("copy equal %b", a == b);
    b = tagged None;
    $display("None equal %b", a == b);
  end
endmodule
