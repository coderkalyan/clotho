// 8.12 step 2: the handle of a covergroup object is copied, but that of an
// embedded covergroup is null in the copy.
module top;
  int v;

  covergroup shared_cg;
    coverpoint v;
  endgroup

  class C;
    int x;
    shared_cg outer = new;
    covergroup cg;
      coverpoint x;
    endgroup
    function new();
      cg = new;
    endfunction
  endclass

  C a, b;
  initial begin
    a = new;
    b = new a;
    $display("covergroup object shared %0d", b.outer == a.outer);
    $display("embedded is null: original %0d, copy %0d", a.cg == null, b.cg == null);
  end
endmodule
