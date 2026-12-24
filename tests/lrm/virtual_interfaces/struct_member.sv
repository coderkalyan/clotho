// A virtual interface can be a structure member; copying copies the handle.
interface bus;
  int x = 0;
endinterface

module top;
  typedef struct {
    virtual bus v;
    int id;
  } slot_t;

  bus a();
  bus b();
  slot_t s, t;

  initial begin
    s = '{b, 7};
    t = s;
    s.v = a;
    t.v.x = 1;
    $display("%0d %0d %0d", t.id, a.x, b.x);
  end
endmodule
