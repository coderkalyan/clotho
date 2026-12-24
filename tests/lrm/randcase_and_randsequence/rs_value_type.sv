// 18.17.7: the value read has the return type of the production, whatever that
// is. Of a queue production that appears twice, each element is a queue.
module top;
  typedef int int_queue[$];

  typedef struct {
    int number;
    string text;
  } pair_t;

  class Packet;
    bit bad;
  endclass

  initial
    randsequence (main)
      main : nibble { $display("4 bits: %b", nibble); }
             wide   { logic [99:0] w = wide; $display("100 bits: %b %b", w[99:96], w[3:0]); }
             ratio  { $display("real: %0.2f", ratio); }
             name   { $display("string: %s", name); }
             packet { Packet p = packet; $display("handle: %0d", p.bad); }
             pair   { pair_t p = pair; $display("struct: %0d %s", p.number, p.text); }
             list(1) list(2)
                    {
                      int_queue q1 = list[1];
                      int_queue q2 = list[2];
                      $display("queue 1: %0d elements, last %0d", q1.size(), q1[0]);
                      $display("queue 2: %0d elements, last %0d", q2.size(), q2[1]);
                    }
           ;
      bit [3:0] nibble       : { return 8'ha5; } ;
      logic [99:0] wide      : { return {4'b1x01, 92'd0, 4'b01x1}; } ;
      real ratio             : { return 1.5; } ;
      string name            : { return "data"; } ;
      Packet packet          : { Packet p = new; p.bad = 1; return p; } ;
      pair_t pair            : { pair_t p; p.number = 6; p.text = "six"; return p; } ;
      int_queue list (int n) : {
                                 int_queue q;
                                 for (int i = 1; i <= n; i++)
                                   q.push_back(n * 10 + i);
                                 return q;
                               } ;
    endsequence
endmodule
