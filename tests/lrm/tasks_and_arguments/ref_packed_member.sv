module top;
  typedef struct packed {
    logic a;
    logic b;
  } pair_t;
  pair_t s;
  task automatic raise(ref logic r);
    r = 1'b1;
  endtask
  initial begin
    raise(s.b);
    $display("s.b=%b", s.b);
  end
endmodule
