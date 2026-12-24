// 23.3.1: a local path hides the top-level one of the same name; $root reaches it.
module leaf #(parameter int ID = 0);
  int v = ID;
endmodule

module inner;
  leaf #(2) b();
endmodule

module mid;
  inner a();
  initial begin
    #1;
    $display("local %0d", a.b.v);
    $display("root %0d", $root.a.b.v);
  end
endmodule

module a;
  leaf #(1) b();
  mid m();
endmodule
