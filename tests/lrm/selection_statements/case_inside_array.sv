// 12.5.4 with 11.4.13: an item that is an unpacked array stands for its
// elements.
module top;
  int primes [3] = '{2, 3, 5};

  task check(int v);
    case (v) inside
      primes:  $display("%0d: prime", v);
      default: $display("%0d: default", v);
    endcase
  endtask

  initial begin
    check(5);
    check(4);
  end
endmodule
