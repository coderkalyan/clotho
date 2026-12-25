module test;
  class box;
    int x;
  endclass
  box h;
  int r;

  task show;
    if (h != null &&& h.x == 1) $display("if: one");
    else $display("if: other");
    r = h != null &&& h.x == 1 ? 1 : 0;
    $display("conditional: %0d", r);
    unique if (h == null) $display("unique if: null");
    else if (h != null &&& h.x == 1) $display("unique if: one");
  endtask

  initial begin
    show;
    h = new;
    h.x = 1;
    show;
  end
endmodule
