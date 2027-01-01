// 23.3.3.2, 15.5, 25.9: a ref port of type event is the event connected to that instance,
// for triggers and waits through a handle. `open` is not among them since a ref port
// cannot be left unconnected (23.3.3.2).
interface bus(ref event e, ref event f);
  int unused;
endinterface

module top;
  event x0, x1, y1;
  bus same(x0, x0);
  bus split(x1, y1);
  virtual bus v0 = same, v1 = split;
  int nx0, nx1, ny1, e0, f0, e1, f1;

  initial forever @(x0) nx0++;
  initial forever @(x1) nx1++;
  initial forever @(y1) ny1++;
  initial forever @(v0.e) e0++;
  initial forever @(v0.f) f0++;
  initial forever @(v1.e) e1++;
  initial forever @(v1.f) f1++;

  initial begin
    #1 -> v0.e;
    #1 -> v1.e;
    #1 ->> v1.f;
    #1 -> v1.f;
    #1 -> x0;
    #1;
    $display("names %0d %0d %0d", nx0, nx1, ny1);
    $display("handles %0d %0d %0d %0d", e0, f0, e1, f1);
    $finish(0);
  end
endmodule
