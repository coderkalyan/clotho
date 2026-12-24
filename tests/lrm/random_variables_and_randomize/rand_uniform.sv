// 18.4.1, 18.3: the named constants of an enum are equally likely, however they
// are spread over the base type. Of 1200 draws each label gets 400 on average.
// A correct simulator fails with probability below 1e-36.
typedef enum {A = 1, B = 2, C = 200} sparse_e;

class P;
  rand sparse_e e;
endclass

module top;
  P p = new;
  int ok, a, b, c;

  initial begin
    repeat (1200) begin
      ok += p.randomize();
      case (p.e)
        A: a++;
        B: b++;
        C: c++;
      endcase
    end
    $display("ok=%0d", ok);
    $display("more than 200: A %0d, B %0d, C %0d", a > 200, b > 200, c > 200);
  end
endmodule
