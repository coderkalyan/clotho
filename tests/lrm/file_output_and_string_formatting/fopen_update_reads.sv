// Every type with "+" opens the file for reading as well as writing. Each round starts
// from a file that holds "abc", writes "X" through the descriptor and reads the first
// character back through the same one.
module fopen_update_reads;
  string types [9] = '{"r+", "r+b", "rb+", "w+", "w+b", "wb+", "a+", "a+b", "ab+"};
  string name = "file_output_and_string_formatting_fopen_update_reads.txt";
  integer f, ch, code;

  initial
    for (int i = 0; i < 9; i++) begin
      f = $fopen(name, "w");
      $fwrite(f, "abc");
      $fclose(f);
      f = $fopen(name, types[i]);
      code = $rewind(f);
      $fwrite(f, "X");
      code = $rewind(f);
      ch = $fgetc(f);
      $fclose(f);
      $display("%s reads %c", types[i], ch[7:0]);
    end
endmodule
