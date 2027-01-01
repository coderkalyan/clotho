// 23.3.3.2, 8.4: instances of a module can connect their class-handle ref ports to
// variables anywhere, and each stores into its own. The objects stay alive as long as
// those variables refer to them, however much else is allocated.
class item;
  int n;
  function new(int n);
    this.n = n;
  endfunction
endclass

class garbage;
  int blob[1000];
endclass

module sub(ref item h, input int delay);
  initial begin
    #0 #delay h = new(h.n + 1);
  end
endmodule

module top;
  item a;
  longint pad[500];
  item b;

  task churn;
    garbage g;
    item t;
    repeat (40000) begin
      g = new;
      t = new(0);
    end
  endtask

  sub s0(b, 3), s1(a, 2);

  initial begin
    foreach (pad[i]) pad[i] = '1;
    a = new(1);
    b = new(10);
    #1 churn();
    #3 churn();
    $display("%0d %0d", a.n, b.n);
  end
endmodule
