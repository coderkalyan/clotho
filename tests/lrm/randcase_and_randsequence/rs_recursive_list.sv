// 18.17.7: the queue example of the clause. The code block after a weight reads
// the values of its list, and the recursion ends at random. Items return
// 1, 2, 3, ... to make their order visible.
module top;
  typedef int int_queue[$];

  function automatic int_queue generate_queue(int low, int high);
    int_queue q;
    int n;
    randsequence ()
      main          : bound(low) list bound(high) ;
      list          : list item := 8 { q = {q, item}; }
                    | item      := 2 { q = {q, item}; }
                    ;
      int item      : { n++; return n; } ;
      bound (int b) : { q = {q, b}; } ;
    endsequence
    return q;
  endfunction

  int_queue q;
  int misplaced, short_lists, long_lists;

  initial begin
    repeat (200) begin
      q = generate_queue(100, 200);
      if (q[0] != 100 || q[q.size() - 1] != 200)
        misplaced++;
      for (int i = 1; i < q.size() - 1; i++)
        if (q[i] != i)
          misplaced++;
      if (q.size() < 3)
        misplaced++;
      else if (q.size() == 3)
        short_lists++;
      else
        long_lists++;
    end
    $display("misplaced: %0d", misplaced);
    $display("one item seen: %0d", short_lists > 0);
    $display("several items seen: %0d", long_lists > 0);
  end
endmodule
