// 18.17, 8.11: code blocks inside a class method reach the properties of the
// object, by this where an argument has the same name.
module top;
  class Adder;
    int n;
    int calls;

    function void go(int k);
      randsequence (main)
        main        : add(k) add(k) ;
        add (int n) : { this.n += n; calls++; } ;
      endsequence
    endfunction
  endclass

  Adder a, b;

  initial begin
    a = new;
    b = new;
    a.go(1);
    b.go(10);
    $display("a: n=%0d calls=%0d", a.n, a.calls);
    $display("b: n=%0d calls=%0d", b.n, b.calls);
  end
endmodule
