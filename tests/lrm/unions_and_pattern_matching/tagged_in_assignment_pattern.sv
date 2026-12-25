module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  typedef struct packed { int id; vint_t v; } item_t;
  item_t s;
  vint_t a [3];

  function automatic void show(vint_t v);
    case (v) matches
      tagged Invalid  : $display("Invalid");
      tagged Valid .n : $display("Valid %0d", n);
    endcase
  endfunction

  initial begin
    s = '{id:7, v:tagged Valid 5};
    $display("id %0d", s.id);
    show(s.v);
    a = '{tagged Invalid, tagged Valid 8, tagged Valid 9};
    foreach (a[i]) show(a[i]);
  end
endmodule
