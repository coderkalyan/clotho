// 6.8 (integer_atom_type [ signing ]), 6.11.3: integer and time take a signing too.
module top;
  integer unsigned n;
  time    signed   t;
  initial begin
    n = '1;
    t = '1;
    $display("integer unsigned %0d", n);
    $display("time signed %0d", t);
  end
endmodule
