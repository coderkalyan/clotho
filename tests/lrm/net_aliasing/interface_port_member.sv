// p.n is a select of the interface port p, not a hierarchical reference.
interface link;
  wire n;
endinterface

module child(link p);
  wire a;
  assign a = 1'b1;
  alias a = p.n;
endmodule

module top;
  link l();
  child u(l);

  initial begin
    #1 $display("n=%b", l.n);
    $finish;
  end
endmodule
