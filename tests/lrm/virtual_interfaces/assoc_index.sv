// Virtual interfaces have ==, so they can index an associative array.
// A null index is valid.
interface bus;
  int x = 0;
endinterface

module top;
  typedef virtual bus VI;
  bus a();
  bus b();
  VI va, same, vb, none;
  int m[VI];

  initial begin
    va = a;
    same = a;
    vb = b;
    m[va] = 1;
    $display("exists %0d %0d", m.exists(same), m.exists(vb));
    m[same] = 2;
    m[vb] = 3;
    m[none] = 4;
    $display("num %0d", m.num());
    $display("values %0d %0d %0d", m[va], m[vb], m[none]);
  end
endmodule
