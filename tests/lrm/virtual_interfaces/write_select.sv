// Selects of a member can be written through a handle.
interface bus;
  logic [7:0] d = 8'h00;
  int mem[4] = '{0, 0, 0, 0};
endinterface

module top;
  bus b();
  virtual bus v;
  int i;

  initial begin
    v = b;
    i = 2;
    v.d[7] = 1;
    v.d[3:0] = 4'hc;
    v.d[i - 1] = 1;
    $display("bits %h", b.d);
    v.mem[i] = 5;
    v.mem[i + 1] = v.mem[i] + 1;
    $display("elements %0d %0d %0d %0d", b.mem[0], b.mem[1], b.mem[2], b.mem[3]);
  end
endmodule
